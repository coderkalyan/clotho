// The constructor passes arguments to an embedded covergroup, separately for
// each object.
module top;
  class C1;
    bit x;
    covergroup cv (int arg);
      option.at_least = arg;
      one: coverpoint x { bins b = {1}; }
    endgroup
    function new(int p1);
      cv = new(p1);
    endfunction
  endclass
  C1 a, b;
  initial begin
    a = new(1);
    b = new(2);
    a.x = 1;
    b.x = 1;
    a.cv.sample();
    b.cv.sample();
    $display("at least 1: %0.0f", a.cv.one.get_inst_coverage());
    $display("at least 2: %0.0f", b.cv.one.get_inst_coverage());
  end
endmodule
