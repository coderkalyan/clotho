// A covergroup declared in a package is a type of that package.
package p;
  bit x;
  covergroup cg;
    one: coverpoint x { bins b = {1}; }
  endgroup : cg
endpackage
module top;
  p::cg c = new;
  initial begin
    p::x = 1;
    c.sample();
    $display("one=%0.0f", c.one.get_inst_coverage());
  end
endmodule
