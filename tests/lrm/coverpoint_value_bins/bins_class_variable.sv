// Bins of a covergroup in a class may not use a property that is not const.
module test;
  class holder;
    int hi;
    bit [3:0] v;

    covergroup cg;
      cp: coverpoint v {
        bins b[] = {[2:hi]};
      }
    endgroup

    function new(int h);
      hi = h;
      cg = new;
    endfunction
  endclass

  holder h4;

  initial begin
    h4 = new(4);
    h4.cg.sample();
  end
endmodule
