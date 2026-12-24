// The derived covergroup can cross a base coverpoint with its own: one of the
// 2 x 2 bins is covered.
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
    bit y;
    covergroup extends cg;
      q: coverpoint y { bins zero = {0}; bins one = {1}; }
      pq: cross p, q;
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.cg.sample();
    $display("pq=%0.0f", d.cg.pq.get_inst_coverage());
  end
endmodule
