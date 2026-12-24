// An instance constant used in bins must be set before the covergroup is
// constructed. The two statements share a line, as either could be reported.
module test;
  class holder;
    const int hi;
    bit [3:0] v;

    covergroup cg;
      cp: coverpoint v {
        bins b[] = {[2:hi]};
      }
    endgroup

    function new(int h);
      cg = new; hi = h;
    endfunction
  endclass

  holder h4;

  initial begin
    h4 = new(4);
    h4.cg.sample();
  end
endmodule
