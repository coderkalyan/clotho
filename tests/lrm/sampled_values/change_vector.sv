// $rose and $fell look at the LSB, $stable and $changed at the whole value, and all of
// them only at the values at the ticks. Bit n of a result is set if the function was
// true at tick n.
module top;
  bit clk;
  logic [3:0] v = 4'b0000;
  int n = 1;
  bit [1:4] rose, fell, stable, changed;

  cover property (@(posedge clk) $rose(v)) rose[n] = 1;
  cover property (@(posedge clk) $fell(v)) fell[n] = 1;
  cover property (@(posedge clk) $stable(v)) stable[n] = 1;
  cover property (@(posedge clk) $changed(v)) changed[n] = 1;

  task tick();
    #5 clk = 1;
    #5 clk = 0;
    n = n + 1;
  endtask

  initial begin
    v = 4'b0010;  // 1: only bit 1 changes
    tick();
    v = 4'b0101;  // 2: the LSB rises
    tick();
    v = 4'b1000;  // 3: the LSB falls
    tick();
    #1 v = 4'b0111;
    #1 v = 4'b1000;  // 4: a change is undone between the ticks
    tick();
    $display("$rose at ticks %b", rose);
    $display("$fell at ticks %b", fell);
    $display("$stable at ticks %b", stable);
    $display("$changed at ticks %b", changed);
  end
endmodule
