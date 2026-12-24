// A covergroup can be declared in a program.
program prog;
  bit x;
  covergroup cg;
    one: coverpoint x { bins b = {1}; }
  endgroup
  cg c = new;
  initial begin
    x = 1;
    c.sample();
    $display("one=%0.0f", c.one.get_inst_coverage());
  end
endprogram
module top;
  prog p();
endmodule
