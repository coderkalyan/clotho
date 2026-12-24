// A covergroup argument cannot be an output.
module top;
  bit x;
  covergroup cg (
    output bit [1:0] q
  );
    is1: coverpoint x { bins b = {1}; }
  endgroup
endmodule
