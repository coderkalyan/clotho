// $sformat is a system task and returns no value, unlike $sformatf.
module sformat_in_expression;
  string s, t;
  initial t = $sformat(s, "%0d", 12);
endmodule
