// LRM 4.9.3, 9.4.2. A blocking write wakes the other processes waiting on the same list,
// however the writing process makes it.
module by_assignment;
  int a, b, x;
  always @(a or b) x = a + b;
  always @(a or b) b = a;
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_function;
  int a, b, x;
  function void copy(); b = a; endfunction
  always @(a or b) x = a + b;
  always @(a or b) copy();
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_nested_call;
  int a, b, x;
  function void inner(); b = a; endfunction
  function void outer(); inner(); endfunction
  always @(a or b) x = a + b;
  always @(a or b) outer();
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_task;
  int a, b, x;
  task copy(); b = a; endtask
  always @(a or b) x = a + b;
  always @(a or b) copy();
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_output;
  int a, b, x;
  function void get(output int r); r = a; endfunction
  always @(a or b) x = a + b;
  always @(a or b) get(b);
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_ref;
  int a, b, x;
  function automatic void put(ref int r, input int v); r = v; endfunction
  always @(a or b) x = a + b;
  always @(a or b) put(b, a);
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_scan;
  int a, b, x;
  (* maybe_unused *) int code;
  always @(a or b) x = a + b;
  always @(a or b) code = $sscanf($sformatf("%0d", a), "%d", b);
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_randomize;
  int a, b, x;
  (* maybe_unused *) int ok;
  always @(a or b) x = a + b;
  always @(a or b) ok = std::randomize(b) with { b == a; };
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_call_in_expression;
  int a, b, x;
  (* maybe_unused *) int y;
  function int copy(); b = a; return 0; endfunction
  always @(a or b) x = a + b;
  always @(a or b) y = 1 + copy();
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_part_write;
  int a, b, x;
  function void copy(); b[3:0] = a[3:0]; endfunction
  always @(a or b) x = a + b;
  always @(a or b) copy();
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module by_cast;
  int a, b, x;
  (* maybe_unused *) int ok;
  always @(a or b) x = a + b;
  // A cast that cannot fail is still a write of its target.
  always @(a or b) ok = $cast(b, byte'(a));
  initial begin #1 b = 7; #1 a = 3; end
endmodule

module top;
  by_assignment  u1();
  by_function    u2();
  by_nested_call u3();
  by_task        u4();
  by_output      u5();
  by_ref         u6();
  by_scan        u7();
  by_randomize   u8();
  by_call_in_expression u9();
  by_part_write  u10();
  by_cast        u11();
  initial begin
    #3 $display("assignment: %0d", u1.x);
    $display("function: %0d", u2.x);
    $display("nested call: %0d", u3.x);
    $display("task: %0d", u4.x);
    $display("output argument: %0d", u5.x);
    $display("ref argument: %0d", u6.x);
    $display("scan: %0d", u7.x);
    $display("randomize: %0d", u8.x);
    $display("call in an expression: %0d", u9.x);
    $display("part write: %0d", u10.x);
    $display("cast: %0d", u11.x);
  end
endmodule
