// Table 11-21: the operands of && || -> <-> and ! are self-determined: they
// take no size from each other or from the left-hand side. a + b is 0.
module test;
  logic [3:0]  a = 4'd15, b = 4'd1;
  logic [15:0] one = 16'd1, zero = 16'd0;
  logic [7:0]  r;
  initial begin
    r = (a + b) && one;
    $display("&& %h", r);
    r = (a + b) || zero;
    $display("|| %h", r);
    r = ((a + b) -> zero);
    $display("-> %h", r);
    r = ((a + b) <-> zero);
    $display("<-> %h", r);
    r = !(a + b);
    $display("! %h", r);
  end
endmodule
