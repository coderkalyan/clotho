// A clock is inferred only for an always or initial procedure. In a function the
// default clocking is used, also when the caller has an inferred clock.
module top;
  bit clk, d;
  int v;

  default clocking cb @(posedge d);
  endclocking

  function automatic int one_back();
    return $past(v);
  endfunction

  function automatic int two_back();
    return $past(v, 2);
  endfunction

  always @(posedge clk)
    $display("%0d: past=%0d two back=%0d", $time, one_back(), two_back());

  initial begin
    v = 1;
    #10 clk = 1;              // 10: v=1
    #2 clk = 0; v = 2;
    #3 d = 1;                 // 15: v=2
    #2 d = 0; v = 3;
    #3 clk = 1;               // 20: v=3
    #2 clk = 0; v = 4;
    #3 d = 1;                 // 25: v=4
    #2 d = 0; v = 5;
    #3 clk = 1;               // 30: v=5
    #5;
  end
endmodule
