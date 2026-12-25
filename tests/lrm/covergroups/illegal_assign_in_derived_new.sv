// An embedded covergroup cannot be assigned in the new of a derived class,
// only in that of the class that declares it.
module top;
  class C;
    bit x;
    covergroup cg;
      one: coverpoint x { bins b = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends C;
    function new();
      super.new();
      cg = new;
    endfunction
  endclass
endmodule
