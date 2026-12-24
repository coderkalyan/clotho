// An embedded covergroup can be sampled at the end of a method of its class.
module top;
  class C;
    bit [1:0] m;
    function void go();
      m = 1;
      m = 2;
    endfunction
    covergroup cg @@(end go);
      is1: coverpoint m { bins b = {1}; }
      is2: coverpoint m { bins b = {2}; }
      is3: coverpoint m { bins b = {3}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    o.go();
    o.m = 3;
    #1;
    $display("1=%0.0f 2=%0.0f 3=%0.0f", o.cg.is1.get_inst_coverage(), o.cg.is2.get_inst_coverage(),
             o.cg.is3.get_inst_coverage());
  end
endmodule
