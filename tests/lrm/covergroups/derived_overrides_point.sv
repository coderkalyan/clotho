// A coverpoint with the name of a base coverpoint takes its place: the base's
// does not contribute (75 if it did).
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
      p: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    d.cg.sample();
    $display("total=%0.0f", d.cg.get_inst_coverage());
  end
endmodule
