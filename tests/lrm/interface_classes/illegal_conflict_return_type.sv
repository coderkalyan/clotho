interface class A;
  pure virtual function bit f();
endclass

interface class B;
  pure virtual function string f();
endclass

class C implements A, B; virtual function bit f(); return 0; endfunction endclass

module top;
endmodule
