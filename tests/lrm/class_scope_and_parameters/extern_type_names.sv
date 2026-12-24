// 8.24: corresponding identifiers must resolve to one declaration, even if the types match.
typedef int T1; typedef int T2;
class C; extern function int f(T1 a); endclass function int C::f(T2 a); return a; endfunction
module t;
endmodule
