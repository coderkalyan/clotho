interface class Root #(type T = int);
endclass

interface class A extends Root#(bit);
endclass

interface class B extends Root#(logic);
endclass

interface class J extends A, B; endclass

module top;
endmodule
