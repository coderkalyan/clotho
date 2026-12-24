// An embedded covergroup cannot be assigned in a method other than new.
module top;
  class C;
    bit x;
    covergroup cg;
      one: coverpoint x { bins b = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void again();
      cg = new;
    endfunction
  endclass
endmodule
