// 14.16.2: the rule that the last value is the only one driven holds for each bit.
// Drives to different bits that mature together all take effect, in one change;
// where drives overlap, the last one counts.
module t;
  bit clk;
  logic [1:0] q = 0, r = 0, s = 0, p = 0;
  wire [1:0] w;
  clocking cb @(posedge clk);
    output q, r, s, p, w;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(q) $display("%0d two bits: %b", $time, q);
  initial begin
    @(cb);
    cb.q[0] <= 1;
    cb.q[1] <= 1;
    cb.r <= 2'b11;
    cb.r[0] <= 0;
    cb.s[0] <= 1;
    cb.s <= 2'b10;
    cb.w[0] <= 1;
    cb.w[1] <= 1;
    cb.p[0] <= ##2 1;
    #1;
    $display("whole, then a bit: %b", r);
    $display("a bit, then whole: %b", s);
    $display("two bits of a net: %b", w);
    @(cb);
    cb.p[1] <= ##1 1;
    #11 $display("two bits from different cycles: %b", p);
  end
endmodule
