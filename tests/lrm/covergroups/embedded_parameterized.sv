// Each specialization of a class declares its own covergroup type, with its
// own constants: type coverage would be 50 for both if they shared one.
module top;
  class C #(int W = 1);
    int x;
    covergroup cg;
      hit: coverpoint x { bins b = {W}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  C #(1) o1;
  C #(2) o2;
  initial begin
    o1 = new;
    o2 = new;
    o1.x = 1;
    o2.x = 1;
    o1.cg.sample();
    o2.cg.sample();
    $display("instance: C#(1)=%0.0f C#(2)=%0.0f", o1.cg.get_inst_coverage(), o2.cg.get_inst_coverage());
    $display("type: C#(1)=%0.0f C#(2)=%0.0f", o1.cg.get_coverage(), o2.cg.get_coverage());
  end
endmodule
