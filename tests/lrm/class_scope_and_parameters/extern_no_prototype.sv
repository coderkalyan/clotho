// 8.24: an out-of-block declaration needs a prototype in the class.
class C; int v; endclass function int C::f(); return 1; endfunction
module t;
endmodule
