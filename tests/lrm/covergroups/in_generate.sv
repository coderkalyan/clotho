// Each generate block instance declares its own covergroup, with its own
// constants.
module top;
  int x;
  for (genvar g = 0; g < 2; g++) begin : gen
    localparam int V = g + 1;
    covergroup cg;
      hit: coverpoint x { bins b = {V}; }
    endgroup
    cg c = new;
  end
  initial begin
    x = 1;
    gen[0].c.sample();
    gen[1].c.sample();
    $display("V=1: %0.0f", gen[0].c.hit.get_inst_coverage());
    $display("V=2: %0.0f", gen[1].c.hit.get_inst_coverage());
  end
endmodule
