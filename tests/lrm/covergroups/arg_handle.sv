// An input argument that is an object handle keeps the handle, not a copy of
// the object: the instance is clocked by, and covers, the object passed to
// new, with the values it has at the sample.
module top;
  class H;
    bit clk;
    bit [1:0] x;
  endclass
  covergroup cg (H h) @(posedge h.clk);
    is1: coverpoint h.x { bins b = {1}; }
    is2: coverpoint h.x { bins b = {2}; }
    is3: coverpoint h.x { bins b = {3}; }
  endgroup
  H h1, h2, h3, v;
  cg a, b;
  initial begin
    h1 = new;
    h2 = new;
    h3 = new;
    v = h1;
    a = new(v);
    v = h2;
    b = new(v);
    v = h3;
    h1.x = 1;
    h2.x = 2;
    h3.x = 3;
    #1 h1.clk = 1;
    #1 $display("h1: a 1=%0.0f 2=%0.0f 3=%0.0f, b 1=%0.0f 2=%0.0f 3=%0.0f",
                a.is1.get_inst_coverage(), a.is2.get_inst_coverage(), a.is3.get_inst_coverage(),
                b.is1.get_inst_coverage(), b.is2.get_inst_coverage(), b.is3.get_inst_coverage());
    h1.x = 3;
    #1 h2.clk = 1;
    #1 $display("h2: a 1=%0.0f 2=%0.0f 3=%0.0f, b 1=%0.0f 2=%0.0f 3=%0.0f",
                a.is1.get_inst_coverage(), a.is2.get_inst_coverage(), a.is3.get_inst_coverage(),
                b.is1.get_inst_coverage(), b.is2.get_inst_coverage(), b.is3.get_inst_coverage());
  end
endmodule
