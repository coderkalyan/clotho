// A wide vector is compared in full, x bits included. It changes only in bit 90, from x
// to 0, before tick 2, and not before tick 3. Bit n of the result is set if $changed was
// true at tick n.
module top;
  bit clk;
  int n = 1;
  logic [99:0] wide;
  bit [1:3] wide_changed;

  cover property (@(posedge clk) $changed(wide)) wide_changed[n] = 1;

  task tick();
    #5 clk = 1;
    #5 clk = 0;
    n = n + 1;
  endtask

  initial begin
    wide = '0;
    wide[90] = 1'bx;
    tick();
    wide[90] = 1'b0;
    tick();
    tick();
    $display("100 bits: changed at ticks %b", wide_changed);
  end
endmodule
