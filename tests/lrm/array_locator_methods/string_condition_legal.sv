// The legal twin of string_condition: a comparison (7.12.1).
module top;
  string q[$] = '{"a", ""};
  string r[$];
  initial begin
    r = q.find(x) with (x != "");
    $display("size %0d", r.size());
  end
endmodule
