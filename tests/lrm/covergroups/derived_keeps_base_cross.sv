// A base cross of an overridden coverpoint still contributes, and still
// crosses the base's coverpoint: 1 of 2 x 2 bins. The total is
// (p 100 + q 50 + pq 25) / 3.
module top;
  class B;
    bit x;
    bit y;
    covergroup cg;
      p: coverpoint x { bins zero = {0}; bins one = {1}; }
      q: coverpoint y { bins zero = {0}; bins one = {1}; }
      pq: cross p, q;
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      p: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    d.cg.sample();
    $display("pq=%0.0f", d.cg.pq.get_inst_coverage());
    $display("total=%0.2f", d.cg.get_inst_coverage());
  end
endmodule
