// A.8.5: this alone is not a variable that can be assigned.
class C;
  int x;
  function void become(C other);
    this = other;
  endfunction
endclass

module top;
  C c;
endmodule
