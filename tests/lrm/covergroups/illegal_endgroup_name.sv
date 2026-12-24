// The name after endgroup must be the name of the covergroup.
module top;
  bit x;
  covergroup cg;
    p: coverpoint x { bins one = {1}; }
  endgroup : gc
endmodule
