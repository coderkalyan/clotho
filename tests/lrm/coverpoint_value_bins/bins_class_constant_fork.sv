// An instance constant used in bins may not be set in a fork-join_none that
// also constructs the covergroup.
module test;
  class holder;
    const int hi;
    bit [3:0] v;

    covergroup cg;
      cp: coverpoint v {
        bins b[] = {[2:hi]};
      }
    endgroup

    function new();
      fork begin hi = 4; cg = new; end join_none
    endfunction
  endclass

  holder h4;

  initial begin
    h4 = new;
    #1 h4.cg.sample();
  end
endmodule
