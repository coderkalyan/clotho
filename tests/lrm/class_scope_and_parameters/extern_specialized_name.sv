// 8.24, 8.25.1: only the class name precedes the name of an out-of-block method; no
// specialization can be given.
class C #(int p = 1); extern function int f(); endclass function int C#(1)::f(); return p; endfunction
module t;
endmodule
