// 6.12.1: a value that the target can hold converts to that value, also above
// the ranges of int and longint.
module top;
  real             r;
  int unsigned     ui;
  longint          l;
  longint unsigned ul;
  time             t;
  initial begin
    r = 3000000000.0;
    ui = r;
    $display("int unsigned %0d", ui);
    r = -5000000000.0;
    l = r;
    $display("longint %0d", l);
    r = 10000000000000000000.0;
    ul = r;
    t = r;
    $display("longint unsigned %0d", ul);
    $display("time %0d", t);
  end
endmodule
