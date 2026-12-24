// For get_coverage() the base and derived covergroups are separate types,
// with no aggregation across them.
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
      option.comment = "derived";
    endgroup
  endclass
  B b;
  D d;
  initial begin
    b = new;
    d = new;
    b.cg.sample();
    d.cg.sample();
    d.x = 1;
    d.cg.sample();
    $display("base=%0.0f", b.cg.get_coverage());
    $display("derived=%0.0f", d.cg.get_coverage());
  end
endmodule
