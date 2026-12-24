// Table 19-2: per_instance is not an option of a coverpoint.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x {
      option.per_instance = 1;
    }
  endgroup
  cg g = new;
endmodule
