// A covergroup argument cannot be an inout.
module top;
  bit x;
  covergroup cg (
    inout bit [1:0] q
  );
    is1: coverpoint x { bins b = {1}; }
  endgroup
endmodule
