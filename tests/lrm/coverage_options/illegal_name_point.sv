// Table 19-2: name is not an option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.name = "a";
    }
  endgroup
  cg g = new;
endmodule
