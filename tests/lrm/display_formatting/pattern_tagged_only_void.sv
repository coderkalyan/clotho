// 21.2.1.6, 7.3.2: the same as pattern_tagged_void for a union whose only member is void,
// so that neither the tag nor the value needs any bits.
module top;
  typedef union tagged {
    void Idle;
  } one_t;
  function automatic bit has(string s, string part);
    for (int i = 0; i + part.len() <= s.len(); i++)
      if (s.substr(i, i + part.len() - 1) == part) return 1;
    return 0;
  endfunction
  one_t u;
  string s;
  initial begin
    u = tagged Idle;
    s = $sformatf("%p", u);
    $display("tag %0d", has(s, "Idle"));
    $display("value %0d", has(s, ":"));
  end
endmodule
