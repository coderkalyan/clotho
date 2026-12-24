interface class I;
endclass

interface class J #(type T = I) extends T; endclass

module top;
endmodule
