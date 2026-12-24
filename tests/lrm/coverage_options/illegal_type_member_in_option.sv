// 19.10: merge_instances is a member of type_option, not of option.
module t;
  bit x;
  covergroup cg;
    option.merge_instances = 1;
    a: coverpoint x;
  endgroup
  cg g = new;
endmodule
