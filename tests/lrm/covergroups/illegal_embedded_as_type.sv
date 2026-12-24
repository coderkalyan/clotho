// An embedded covergroup's name is a variable, not a type.
module top;
  class C;
    bit x;
    covergroup cov;
      one: coverpoint x { bins b = {1}; }
    endgroup
    cov other;
  endclass
endmodule
