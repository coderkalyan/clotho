// The value change functions compare sampled values: v is n at tick n, although it
// changes to n + 1 in the time step of the tick. Bit n of a result is set if the
// function was true at tick n.
module top;
  bit clk;
  int v = 1;
  int n = 1;
  bit [1:3] rose, fell, stable, changed;

  cover property (@(posedge clk) $rose(v)) rose[n] = 1;
  cover property (@(posedge clk) $fell(v)) fell[n] = 1;
  cover property (@(posedge clk) $stable(v)) stable[n] = 1;
  cover property (@(posedge clk) $changed(v)) changed[n] = 1;

  initial begin
    repeat (3) begin
      #5 v = n + 1;
      clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
    $display("$rose at ticks %b", rose);
    $display("$fell at ticks %b", fell);
    $display("$stable at ticks %b", stable);
    $display("$changed at ticks %b", changed);
  end
endmodule
