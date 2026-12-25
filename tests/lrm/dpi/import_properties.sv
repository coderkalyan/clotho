// 35.5.4: functions can be pure or context, tasks can be context.
module t;
  import "DPI-C" pure function real imp_pure(real x);
  import "DPI-C" context function void imp_ctx_fn(output int v);
  import "DPI-C" context task imp_ctx_tk(inout int v);
  import "DPI-C" pure linked_pure = function int imp_pure_linked(input int a, b);
  import "DPI-C" context linked_ctx = task imp_ctx_linked();
  initial $display("properties accepted");
endmodule
