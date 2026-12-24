// covergroup extends is allowed only within a class.
module top;
  bit x;
  covergroup cg;
    p: coverpoint x { bins one = {1}; }
  endgroup
  covergroup extends cg;
    q: coverpoint x { bins zero = {0}; }
  endgroup
endmodule
