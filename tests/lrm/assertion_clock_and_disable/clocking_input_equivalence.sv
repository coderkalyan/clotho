// 16.18: assertions a2 to a4 of the example are equivalent; each acts on the a sampled at the tick.
// a falls together with the edge at 15 and rises together with the edge at 25.
module t;
  bit clk;
  bit a = 1;
  string fails[2:4];
  function automatic void note(int k);
    fails[k] = {fails[k], $sformatf(" %0d", $time)};
  endfunction
  clocking cb_with_input @(posedge clk);
    input #1step a;
    property p1; a; endproperty
  endclocking
  clocking cb_without_input @(posedge clk);
    property p1; a; endproperty
  endclocking
  property p2; @(posedge clk) cb_with_input.a; endproperty
  a2: assert property (cb_with_input.p1) else note(2);
  a3: assert property (p2) else note(3);
  a4: assert property (cb_without_input.p1) else note(4);
  initial begin
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1; a = 0;
    #5 clk = 0;
    #5 clk = 1; a = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
    $display("input named in the block:%s", fails[2]);
    $display("input named outside:%s", fails[3]);
    $display("no input in the block:%s", fails[4]);
    $finish;
  end
endmodule
