// 18.12: std::randomize() draws the elements of the arrays and queues it is
// given, without resizing them, and leaves other variables alone.
module top;
  int d[], empty[], other[];
  int q[$];
  int ok, drawn_d, drawn_q, drawn_other, apart_d, apart_q;

  initial begin
    d = new[6];
    other = new[3];
    repeat (4) q.push_back(0);
    ok = std::randomize(d, q, empty);
    foreach (d[i]) if (d[i] != 0) drawn_d++;
    foreach (q[i]) if (q[i] != 0) drawn_q++;
    foreach (other[i]) if (other[i] != 0) drawn_other++;
    for (int i = 0; i + 1 < d.size(); i++) if (d[i] != d[i + 1]) apart_d++;
    for (int i = 0; i + 1 < q.size(); i++) if (q[i] != q[i + 1]) apart_q++;
    $display("ok=%0d", ok);
    $display("d: size=%0d drawn=%0d apart=%0d", d.size(), drawn_d, apart_d);
    $display("q: size=%0d drawn=%0d apart=%0d", q.size(), drawn_q, apart_q);
    $display("empty: size=%0d", empty.size());
    $display("other: size=%0d drawn=%0d", other.size(), drawn_other);
  end
endmodule
