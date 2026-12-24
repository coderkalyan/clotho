// 8.24: a return type defined in the class needs the class scope.
typedef real T;
class C; typedef int T; extern function T f(); endclass function T C::f(); return 1; endfunction
module t;
endmodule
