// 16.14.1, example env_prop: the disable iff clause may precede the clocking event.
module top;
  bit clk, b, c;
  bit [1:0] a;

  task tick(bit [1:0] va, bit vb, bit vc);
    a = va; b = vb; c = vc;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  property abc(a, b, c);
    disable iff (a == 2) @(posedge clk) not (b ##1 c);
  endproperty

  env_prop: assert property (abc(a, b, c))
    $display("%0d env_prop passed.", $time);
  else
    $display("%0d env_prop failed.", $time);

  initial begin
    tick(0, 0, 0);  // passes: no b
    tick(2, 0, 0);  // disabled
    tick(0, 1, 0);
    tick(0, 1, 1);  // the attempt of tick 3 fails
    tick(2, 0, 0);  // the attempts of ticks 4 and 5 are disabled
  end
endmodule
