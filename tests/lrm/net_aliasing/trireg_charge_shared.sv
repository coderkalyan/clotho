// Aliased trireg nets are one storage node: both names hold the last value
// driven through either. A charge strength of medium is the default, so m and
// n agree.
module top;
  trireg a, b;
  trireg (medium) m;
  trireg n;
  logic da, db;
  assign a = da;
  assign b = db;
  assign m = da;
  alias a = b;
  alias m = n;

  initial begin
    da = 1'b1; db = 1'bz;
    #1 da = 1'bz;
    #1 $display("after a drove 1: a=%b b=%b", a, b);
    $display("medium given and by default: m=%b n=%b", m, n);
    db = 1'b0;
    #1 db = 1'bz;
    #1 $display("after b drove 0: a=%b b=%b", a, b);
    $finish;
  end
endmodule
