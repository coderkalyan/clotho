// 9.2.2.2.1 b), 6.5: a block that reads v and writes v[0] has v[7:1] in its list
// and not v[0]. The clause leaves this open; it is a ruling.
module top;
  logic [7:0] v = 8'h00;
  logic [7:0] y;
  logic a = 0;

  always_comb begin
    v[0] <= a;
    y = v;
  end

  initial begin
    #1 v[7:1] = 7'd1;
    #1 $display("v[7:1] changed: y=%b", y);
    a = 1;
    #1 $display("v[0] changed: v=%b y=%b", v, y);
  end
endmodule
