// The compilation-unit scope can contain a covergroup, as a package can.
bit x;
covergroup cg;
  one: coverpoint x { bins b = {1}; }
endgroup
module top;
  cg c = new;
  initial begin
    x = 1;
    c.sample();
    $display("one=%0.0f", c.one.get_inst_coverage());
  end
endmodule
