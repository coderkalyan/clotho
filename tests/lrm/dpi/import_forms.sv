// 35.5.4: the forms of an import declaration; none of them is called.
module t;
  import "DPI-C" function void imp_void_empty();
  import "DPI-C" function void imp_void_bare;
  import "DPI-C" function int imp_int(input int a, output int b, inout int c);
  import "DPI-C" task imp_task(input string s, bit [511:0] packet);
  import "DPI-C" task imp_task_bare;
  import "DPI-C" linked_fn = function int imp_fn(int a);
  import "DPI-C" linked_tk = task imp_tk(output int a);
  initial $display("imports declared");
endmodule
