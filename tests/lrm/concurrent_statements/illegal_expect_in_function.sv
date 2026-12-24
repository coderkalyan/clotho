// 13.4 a): a function shall not contain an expect statement.
module top;
  bit clk, a;

  function void wait_a();
    expect (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);
  endfunction

  initial wait_a();

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
