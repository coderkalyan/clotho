// 20.6.2, 6.24.3: the size is the sum over every element, whatever contains it.
module top;
  string sm[int];
  string sa[3];
  int    qd[$][$];
  int    qf[$][2];
  int    aa[string];
  struct {
    int    i;
    string s;
    int    q[$];
  } st;
  initial begin
    sm[1] = "abc";
    sm[2] = "de";
    sa[0] = "a";
    sa[1] = "bc";
    sa[2] = "def";
    qd[0] = '{1, 2};
    qd[1] = '{3};
    qf.push_back('{1, 2});
    qf.push_back('{3, 4});
    aa["x"] = 1;
    aa["yy"] = 2;
    aa["zzz"] = 3;
    st.s = "hi";
    st.q = '{1, 2, 3};
    $display("associative array of strings %0d", $bits(sm));
    $display("fixed-size array of strings %0d", $bits(sa));
    $display("queue of queues %0d", $bits(qd));
    $display("queue of fixed-size arrays %0d", $bits(qf));
    $display("string index %0d", $bits(aa));
    $display("struct with string and queue %0d", $bits(st));
  end
endmodule
