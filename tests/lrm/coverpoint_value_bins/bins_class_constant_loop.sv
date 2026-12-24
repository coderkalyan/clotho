// An instance constant used in bins may not be set in the body of a loop that
// also constructs the covergroup, even a loop that runs once.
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
      repeat (1) begin hi = h; cg = new; end
    endfunction
  endclass

  holder h4;

  initial begin
    h4 = new(4);
    h4.cg.sample();
  end
endmodule
