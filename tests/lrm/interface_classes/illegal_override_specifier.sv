interface class I;
  pure virtual function int f();
endclass

interface class J extends I;
  pure virtual function :extends int f();
endclass

module top;
endmodule
