// A cross with the name of a base cross takes its place. The total is
// (p 50 + q 50 + r 100 + pq 50) / 4; 55 if the base's pq contributed too.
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
      r: coverpoint x { bins one = {1}; }
      pq: cross q, r;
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
