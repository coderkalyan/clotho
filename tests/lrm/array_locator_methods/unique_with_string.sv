// unique compares the string values of the with expression (7.12.1).
module top;
  string q[$] = '{"Ab", "c", "aB"};
  string r[$];
  int ab, c;
  initial begin
    r = q.unique(s) with (s.tolower);
    foreach (r[i]) begin
      if (r[i] == "Ab" || r[i] == "aB") ab++;
      if (r[i] == "c") c++;
    end
    $display("size %0d", r.size());
    $display("Ab or aB: %0d", ab);
    $display("c: %0d", c);
  end
endmodule
