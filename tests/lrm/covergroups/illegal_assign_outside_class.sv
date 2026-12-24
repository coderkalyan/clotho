// An embedded covergroup cannot be assigned from outside its class.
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
  C o = new;
  initial o.cg = new;
endmodule
