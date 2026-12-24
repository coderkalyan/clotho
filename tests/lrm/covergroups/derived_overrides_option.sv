// An option in the derived covergroup overrides the base's, for the derived
// covergroup only.
module top;
  class B;
    bit x;
    covergroup cg;
      option.weight = 10;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      option.weight = 1;
    endgroup
  endclass
  B b;
  D d;
  initial begin
    b = new;
    d = new;
    $display("base=%0d derived=%0d", b.cg.option.weight, d.cg.option.weight);
  end
endmodule
