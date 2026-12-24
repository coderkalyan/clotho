// The base's coverpoints also belong to the derived covergroup and count in
// its coverage: (50 + 100) / 2.
module top;
  class B;
    bit x;
    covergroup cg;
      p: coverpoint x { bins zero = {0}; bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    d.cg.sample();
    $display("p=%0.0f", d.cg.p.get_inst_coverage());
    $display("total=%0.0f", d.cg.get_inst_coverage());
  end
endmodule
