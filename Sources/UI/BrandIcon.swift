import AppKit

/// GGUsage 抽象双 G 图标与 Provider 迷你徽标渲染器（纯 CoreGraphics，零外部图片资源）。
/// 寓意：左 G = Grok (Cursor 第一方生态)，右 G = Antigravity (Google Gemini IDE/桌面端)。
enum BrandIcon {

    /// 菜单栏与面板头部的抽象派双 G 彩色图标（支持任意尺寸无损矢量绘制）
    static func makeGGIcon(size: CGFloat) -> NSImage {
        let s = size / 100.0
        let image = NSImage(size: NSSize(width: size, height: size))
        image.lockFocus()
        defer { image.unlockFocus() }

        guard let ctx = NSGraphicsContext.current?.cgContext else { return image }
        ctx.setAllowsAntialiasing(true)
        ctx.setShouldAntialias(true)

        // ---- 左 G（Grok / Cursor：蓝 → 紫 → 粉橙渐变） ----
        drawStylizedG(
            in: ctx,
            center: CGPoint(x: 26 * s, y: 52 * s),
            radius: 17.5 * s,
            lineWidth: 9.5 * s,
            colors: [
                NSColor(calibratedRed: 0.30, green: 0.45, blue: 0.98, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.62, green: 0.33, blue: 0.96, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.96, green: 0.34, blue: 0.56, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.99, green: 0.62, blue: 0.24, alpha: 1).cgColor,
            ],
            locations: [0.0, 0.38, 0.72, 1.0]
        )

        // ---- 右 G（Antigravity / Gemini：青 → 翡翠绿 → Google 蓝渐变） ----
        drawStylizedG(
            in: ctx,
            center: CGPoint(x: 74 * s, y: 48 * s),
            radius: 17.5 * s,
            lineWidth: 9.5 * s,
            colors: [
                NSColor(calibratedRed: 0.09, green: 0.78, blue: 0.88, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.16, green: 0.84, blue: 0.58, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.26, green: 0.52, blue: 0.96, alpha: 1).cgColor,
            ],
            locations: [0.0, 0.50, 1.0]
        )

        // ---- 抽象点缀：中上方暖橙圆点 + 中下方星芒白点 ----
        ctx.setFillColor(NSColor(calibratedRed: 0.99, green: 0.64, blue: 0.22, alpha: 0.96).cgColor)
        ctx.fillEllipse(in: CGRect(x: 45 * s, y: 76 * s, width: 10 * s, height: 10 * s))

        drawSparkle(
            in: ctx,
            center: CGPoint(x: 50 * s, y: 19 * s),
            outerRadius: 8.5 * s,
            innerRadius: 2.8 * s,
            color: NSColor.white.withAlphaComponent(0.92).cgColor
        )

        return image
    }

    /// Cursor / Grok 卡片迷你徽标
    static func makeCursorBadge(size: CGFloat) -> NSImage {
        let s = size / 100.0
        let image = NSImage(size: NSSize(width: size, height: size))
        image.lockFocus()
        defer { image.unlockFocus() }
        guard let ctx = NSGraphicsContext.current?.cgContext else { return image }
        ctx.setAllowsAntialiasing(true)

        drawStylizedG(
            in: ctx,
            center: CGPoint(x: 50 * s, y: 50 * s),
            radius: 33 * s,
            lineWidth: 16 * s,
            colors: [
                NSColor(calibratedRed: 0.28, green: 0.48, blue: 0.98, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.60, green: 0.34, blue: 0.97, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.96, green: 0.35, blue: 0.56, alpha: 1).cgColor,
                NSColor(calibratedRed: 0.99, green: 0.62, blue: 0.24, alpha: 1).cgColor,
            ],
            locations: [0.0, 0.38, 0.72, 1.0]
        )
        return image
    }

    /// Antigravity 2.0 / Gemini 卡片迷你徽标
    static func makeAntigravityBadge(size: CGFloat) -> NSImage {
        let s = size / 100.0
        let image = NSImage(size: NSSize(width: size, height: size))
        image.lockFocus()
        defer { image.unlockFocus() }
        guard let ctx = NSGraphicsContext.current?.cgContext else { return image }
        ctx.setAllowsAntialiasing(true)

        // 外轨道圆弧 + 中心 Gemini 四芒星
        ctx.saveGState()
        let ring = CGMutablePath()
        ring.addArc(center: CGPoint(x: 50 * s, y: 50 * s), radius: 36 * s,
                    startAngle: deg2rad(20), endAngle: deg2rad(320), clockwise: false)
        let stroked = ring.copy(strokingWithWidth: 11 * s, lineCap: .round, lineJoin: .round, miterLimit: 10)
        ctx.addPath(stroked)
        ctx.clip()
        let colors = [
            NSColor(calibratedRed: 0.08, green: 0.79, blue: 0.89, alpha: 1).cgColor,
            NSColor(calibratedRed: 0.18, green: 0.84, blue: 0.56, alpha: 1).cgColor,
            NSColor(calibratedRed: 0.26, green: 0.52, blue: 0.96, alpha: 1).cgColor,
        ] as CFArray
        if let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 0.5, 1]) {
            let b = stroked.boundingBox
            ctx.drawLinearGradient(grad, start: CGPoint(x: b.minX, y: b.minY), end: CGPoint(x: b.maxX, y: b.maxY), options: [])
        }
        ctx.restoreGState()

        drawSparkle(
            in: ctx,
            center: CGPoint(x: 52 * s, y: 50 * s),
            outerRadius: 22 * s,
            innerRadius: 7.5 * s,
            color: NSColor(calibratedRed: 0.24, green: 0.86, blue: 0.72, alpha: 1).cgColor
        )
        return image
    }

    /// 1024×1024 App 图标主图（深邃星夜圆角底 + 发光双 G + 底部双段计量弧）
    static func makeAppIcon(size: CGFloat) -> NSImage {
        let s = size
        let img = NSImage(size: NSSize(width: s, height: s))
        img.lockFocus()
        defer { img.unlockFocus() }

        guard let ctx = NSGraphicsContext.current?.cgContext else { return img }
        ctx.setAllowsAntialiasing(true)

        let rect = NSRect(origin: .zero, size: NSSize(width: s, height: s))
        let rounded = NSBezierPath(roundedRect: rect, xRadius: s * 0.22, yRadius: s * 0.22)
        let bgGrad = NSGradient(colors: [
            NSColor(calibratedRed: 0.14, green: 0.17, blue: 0.34, alpha: 1),
            NSColor(calibratedRed: 0.06, green: 0.08, blue: 0.17, alpha: 1),
        ])!
        bgGrad.draw(in: rounded, angle: -65)

        // 顶部柔和玻璃高光
        ctx.saveGState()
        rounded.addClip()
        let glowColors = [
            NSColor(calibratedRed: 0.42, green: 0.56, blue: 0.98, alpha: 0.22).cgColor,
            NSColor.clear.cgColor,
        ] as CFArray
        if let glow = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: glowColors, locations: [0, 1]) {
            ctx.drawRadialGradient(
                glow,
                startCenter: CGPoint(x: s * 0.35, y: s * 0.85),
                startRadius: 0,
                endCenter: CGPoint(x: s * 0.35, y: s * 0.85),
                endRadius: s * 0.65,
                options: []
            )
        }
        ctx.restoreGState()

        // 中央双 G 图标
        let ggSize = s * 0.72
        let gg = makeGGIcon(size: ggSize)
        gg.draw(in: NSRect(
            x: (s - ggSize) / 2,
            y: (s - ggSize) / 2 + s * 0.05,
            width: ggSize,
            height: ggSize
        ))

        // 底部双段计量弧（象征 Grok & Antigravity 双池实时监控）
        let leftGauge = NSBezierPath()
        leftGauge.appendArc(withCenter: NSPoint(x: s * 0.5, y: s * 0.42), radius: s * 0.33,
                            startAngle: 215, endAngle: 264, clockwise: false)
        leftGauge.lineWidth = s * 0.036
        leftGauge.lineCapStyle = .round
        NSColor(calibratedRed: 0.96, green: 0.42, blue: 0.54, alpha: 0.92).setStroke()
        leftGauge.stroke()

        let rightGauge = NSBezierPath()
        rightGauge.appendArc(withCenter: NSPoint(x: s * 0.5, y: s * 0.42), radius: s * 0.33,
                             startAngle: 276, endAngle: 325, clockwise: false)
        rightGauge.lineWidth = s * 0.036
        rightGauge.lineCapStyle = .round
        NSColor(calibratedRed: 0.16, green: 0.85, blue: 0.66, alpha: 0.92).setStroke()
        rightGauge.stroke()

        return img
    }

    // MARK: - 矢量原语

    private static func drawStylizedG(
        in ctx: CGContext,
        center: CGPoint,
        radius: CGFloat,
        lineWidth: CGFloat,
        colors: [CGColor],
        locations: [CGFloat]
    ) {
        ctx.saveGState()
        defer { ctx.restoreGState() }

        let path = CGMutablePath()
        // 从右上 40° 逆时针扫过 90°(上) → 180°(左) → 270°(下) → 352°(右中)，再向左内收形成 G 横杠
        path.addArc(
            center: center,
            radius: radius,
            startAngle: deg2rad(42),
            endAngle: deg2rad(352),
            clockwise: false
        )
        let barY = center.y - radius * 0.12
        path.addLine(to: CGPoint(x: center.x + radius * 0.98, y: barY))
        path.addLine(to: CGPoint(x: center.x + radius * 0.04, y: barY))

        let stroked = path.copy(
            strokingWithWidth: lineWidth,
            lineCap: .round,
            lineJoin: .round,
            miterLimit: 10
        )
        ctx.addPath(stroked)
        ctx.clip()

        let bounds = stroked.boundingBox
        if let grad = CGGradient(
            colorsSpace: CGColorSpaceCreateDeviceRGB(),
            colors: colors as CFArray,
            locations: locations
        ) {
            ctx.drawLinearGradient(
                grad,
                start: CGPoint(x: bounds.minX, y: bounds.maxY),
                end: CGPoint(x: bounds.maxX, y: bounds.minY),
                options: []
            )
        }
    }

    private static func drawSparkle(
        in ctx: CGContext,
        center: CGPoint,
        outerRadius: CGFloat,
        innerRadius: CGFloat,
        color: CGColor
    ) {
        ctx.saveGState()
        defer { ctx.restoreGState() }

        let star = CGMutablePath()
        for i in 0..<8 {
            let angle = CGFloat(i) * (.pi / 4.0)
            let r = (i % 2 == 0) ? outerRadius : innerRadius
            let pt = CGPoint(x: center.x + cos(angle) * r, y: center.y + sin(angle) * r)
            if i == 0 {
                star.move(to: pt)
            } else {
                star.addLine(to: pt)
            }
        }
        star.closeSubpath()
        ctx.addPath(star)
        ctx.setFillColor(color)
        ctx.fillPath()
    }

    private static func deg2rad(_ degrees: CGFloat) -> CGFloat {
        degrees * .pi / 180
    }
}
