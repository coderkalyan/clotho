// 23.10.3: overriding T with a class makes the default of p an illegal assignment.
class C;
endclass
module M #(type T = int, T p = 7); endmodule module top; M #(C) u(); endmodule
