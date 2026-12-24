// A coverpoint names the variable visible where the covergroup is declared,
// not one that hides it where the instance is created.
module top;
  bit [1:0] x;
  covergroup cg;
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  initial begin
    x = 1;
    begin : inner
      bit [1:0] x;
      cg c;
      x = 2;
      c = new;
      c.sample();
      $display("1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
    end
  end
endmodule
