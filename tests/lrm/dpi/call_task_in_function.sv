// 35.2.1, 13.4: an imported task is a task, so a function cannot enable it.
module t;
  import "DPI-C" task imp_a(input int a);
  function void f();
    imp_a(1);
  endfunction
  initial $display("illegal");
endmodule
