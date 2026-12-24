// At a tick at time 0 the sampled value is the default one: the declared initial value,
// or else the default of the type, also for a net that is driven. The second tick is
// at time 5. The expected values for tick 1 are initial values, since they are sampled
// at time 0 too.
module top;
  bit clk;
  int n = 1;
  int declared = 1;
  logic [3:0] undeclared;
  wire driven = 1'b1;
  int declared_value = 1;
  logic [3:0] undeclared_value = 4'bxxxx;
  logic driven_value = 1'bx;
  bit [1:2] declared_ok, undeclared_ok, driven_ok;

  cover property (@(posedge clk) $sampled(declared) === declared_value)
    declared_ok[n] = 1;
  cover property (@(posedge clk) $sampled(undeclared) === undeclared_value)
    undeclared_ok[n] = 1;
  cover property (@(posedge clk) $sampled(driven) === driven_value)
    driven_ok[n] = 1;

  initial begin
    declared = 2;
    undeclared = 4'b0101;
    #0 clk = 1;
    #2 clk = 0;
    n = 2;
    declared_value = 2;
    undeclared_value = 4'b0101;
    driven_value = 1'b1;
    #3 clk = 1;
    #5;
    $display("initialized variable: holds at ticks %b", declared_ok);
    $display("uninitialized variable: holds at ticks %b", undeclared_ok);
    $display("net: holds at ticks %b", driven_ok);
  end
endmodule
