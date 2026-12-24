// A property whose type is a covergroup declared outside the class is not an
// embedded covergroup, and any method can assign it.
module top;
  bit x;
  covergroup cg;
    one: coverpoint x { bins b = {1}; }
  endgroup
  class C;
    cg h;
    function void make();
      h = new;
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    o.make();
    x = 1;
    o.h.sample();
    $display("%0.0f", o.h.one.get_inst_coverage());
  end
endmodule
