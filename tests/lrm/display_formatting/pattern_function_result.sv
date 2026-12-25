// %p takes the result of a function that returns an aggregate, and calls the
// function once. White space and, for the array, index labels are removed.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  typedef int trio_t [3];
  int calls = 0;
  function automatic pair_t next_pair();
    calls++;
    return '{calls, calls * 10};
  endfunction
  function automatic trio_t make_trio();
    return '{4, 5, 6};
  endfunction
  function automatic string squeeze(string s);
    string r = "";
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) != " " && s.substr(i, i) != "\n" && s.substr(i, i) != "\t")
        r = {r, s.substr(i, i)};
    return r;
  endfunction
  string s;
  initial begin
    s = squeeze($sformatf("%p", next_pair()));
    $display("struct %s calls %0d", s, calls);
    s = squeeze($sformatf("%p", next_pair()));
    $display("struct %s calls %0d", s, calls);
    s = squeeze($sformatf("%p", make_trio()));
    if (s == "'{4,5,6}" || s == "'{0:4,1:5,2:6}") $display("array ok");
    else $display("array %s", s);
  end
endmodule
