// The syntax allows the comma of an omitted clocking event; the clock is inferred. Bit n
// of a result is set if the function was true at tick n.
module top;
  bit clk, v;
  int n = 1;
  bit [1:2] rose, past;

  cover property (@(posedge clk) $rose(v, )) rose[n] = 1;
  cover property (@(posedge clk) $past(v, , , )) past[n] = 1;

  initial begin
    v = 1;
    #5 clk = 1;
    #5 clk = 0;
    n = 2;
    #5 clk = 1;
    #5;
    $display("$rose at ticks %b", rose);
    $display("$past at ticks %b", past);
  end
endmodule
