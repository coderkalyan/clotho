// "1800-2009" reserves the words of Table 22-5, such as unique0, but not the four
// that 1800-2012 added, Table 22-6 (22.14.7).
`begin_keywords "1800-2009"
module t;
  int implements = 1, interconnect = 1, nettype = 1, soft = 1;
  initial begin
    $display("%0d", implements + interconnect + nettype + soft);
    unique0 if (soft == 1) $display("unique0");
  end
endmodule
`end_keywords
