// 18.4, 7.6: an array assignment copies the elements, so randomizing one array
// does not change arrays that were assigned from it or to it.
module top;
  class C;
    rand int d[];
    rand int q[$];
  endclass

  C p = new;
  C other = new;
  int source[], copy[$];
  int kept_source, kept_copy, kept_other;

  initial begin
    source = '{11, 12, 13, 14};
    p.d = source;
    other.d = p.d;
    for (int i = 0; i < 4; i++) p.q.push_back(11 + i);
    copy = p.q;
    void'(p.randomize());
    foreach (source[i]) if (source[i] == 11 + i) kept_source++;
    foreach (copy[i]) if (copy[i] == 11 + i) kept_copy++;
    foreach (other.d[i]) if (other.d[i] == 11 + i) kept_other++;
    $display("source=%0d copy=%0d other=%0d", kept_source, kept_copy,
             kept_other);
  end
endmodule
