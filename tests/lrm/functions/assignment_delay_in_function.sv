// 13.4 a): nor a delay inside a blocking assignment.
module top;
  int x;

  function void f();
    x = #1 2;
  endfunction

  initial $display("done");
endmodule
